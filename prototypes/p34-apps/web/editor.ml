(* A term tab: a large buffer bound to one draft entry, the entry's status
   (its value, or the first stage that failed, or the names it still needs),
   and the name's history over the commits. *)
open! Core
open! Bonsai_web
open P34_substrate
open Ui

type ctx =
  { wh : string (* the working state, built in the tree's shape *)
  ; head_draft : Working.draft
  ; draft : Working.draft
  }

let ctx_of (w : Working.t) =
  (* marks are against the change's base: what this change did *)
  { wh = Model.working_head_of w
  ; head_draft = Working.draft_of ~opened:w.opened ~base:(Some w.base) (Model.st ()) w.base
  ; draft = w.draft
  }
;;

(* p31: what the marked checker says about a term: its type, and its marks *)
type typing =
  { ty : string
  ; marks : string list
  ; indet : string option
    (* the value hit a hole or a mark somewhere (perhaps in a term it uses) *)
  ; own_gaps : string list (* holes and unknown types in this term (Health) *)
  ; via : string list (* terms it uses, directly or not, that have gaps of their own *)
  ; aliases : string list (* names wired to a path their spelling does not say *)
  }

type status =
  | Ok of string * string list * typing
    (* the value's hash; names open on its own, wired from above; its type *)
  | Bad of string
  | Open of bool * string list (* probably a typo; explanations *)
  | Unknown

let typing_of = function
  | None -> { ty = "?"; marks = []; indet = None; own_gaps = []; via = []; aliases = [] }
  | Some h ->
    (match Model.get h with
     | Some (Store.Typed (m, ty)) ->
       { ty = Ty.show ty
       ; marks = List.map (Linked.marks m) ~f:Linked.show_mark
       ; indet = None
       ; own_gaps = []
       ; via = []
       ; aliases = []
       }
     | _ -> { ty = "?"; marks = []; indet = None; own_gaps = []; via = []; aliases = [] })
;;

(* the tree's terms at wired, by hash, to name what a term relies on *)
let wired_names : (string, (string * string list) list) Hashtbl.t = Hashtbl.create (module String)

let wired_name wh d =
  let names =
    Hashtbl.find_or_add wired_names wh ~default:(fun () ->
      List.map (Translate.flatten (Model.st ()) (Translate.at (Model.st ()) Store.L_wired wh)) ~f:(fun (p, h) -> h, p))
  in
  Option.map (List.Assoc.find names d ~equal:String.equal) ~f:Model.path_key

let name_of_wired wh d = Option.value (wired_name wh d) ~default:("#" ^ String.prefix d 6)
;;

let status_of (c : ctx) p =
  let at level = Model.term_at_level level c.wh p in
  let fail_at level = Option.bind (at level) ~f:Model.failure_msg in
  match fail_at Store.L_named with
  | Some msg -> Bad ("parse " ^ msg)
  | None ->
    match fail_at Store.L_resolved with
    | Some msg -> Bad msg
    | None ->
    (match fail_at Store.L_linked with
     | Some msg -> Bad ("link: " ^ msg)
     | None ->
       let dir = List.drop_last_exn p in
       (* what runs is the wired form: its containers have filled what they
          wire; what the term leaves open on its own is only a note *)
       let own_open = Option.value_map (at Store.L_linked) ~default:[] ~f:(Store.free_closure (Model.st ())) in
       (match at Store.L_wired with
        | None -> Unknown
        | Some l ->
          (match Store.free_closure (Model.st ()) l with
           | [] ->
             (match at Store.L_value with
              | Some v ->
                (match Model.failure_msg v with
                 | Some msg -> Bad msg
                 | None ->
                   (* types name the modules they mention as this tree does *)
                   let t = Ty.with_names (wired_name c.wh) (fun () -> typing_of (at Store.L_typed)) in
                   (* p31: each mark with the subterm it is on, as written *)
                   let t =
                     match
                       Option.bind (at Store.L_typed) ~f:Model.get, Option.bind (at Store.L_named) ~f:Model.get
                     with
                     | Some (Store.Typed (m, _)), Some (Store.Named n) ->
                       Ty.with_names (wired_name c.wh) (fun () ->
                         { t with
                           marks =
                             List.map (Report.locate n m) ~f:(fun (k : Report.mark) ->
                               if String.is_empty k.at then k.message else k.message ^ "  at  " ^ k.at)
                         })
                     | _ -> t
                   in
                   let health = Health.of_wired (Model.st ()) l in
                   Ok
                     ( v
                     , own_open
                     , { t with
                         indet = Store.undetermined (Model.st ()) v
                       ; own_gaps = health.own.holes @ health.own.unknowns
                       ; via = List.map health.via ~f:(name_of_wired c.wh)
                       ; aliases =
                           (match Model.item_at c.draft p with
                            | Some (Working.Text src) ->
                              List.filter_map (Report.names_of c.draft p src) ~f:(fun (n : Report.name) ->
                                if n.alias
                                then
                                  Some
                                    (sprintf "↪ %s means %s (wired in %s)" n.name
                                       (Option.value n.reaches ~default:"?")
                                       (Option.value n.wired_in ~default:"?"))
                                else None)
                            | _ -> [])
                       } ))
              | None -> Unknown)
           | frees ->
             let why = List.map frees ~f:(Model.explain_free c.draft dir) in
             let typo = List.exists why ~f:(fun s -> String.is_substring s ~substring:"did you mean") in
             Open (typo, why))))
;;

let status_class = function
  | Ok (_, _, { marks = _ :: _; _ }) -> "marked"
  | Ok (_, _, { indet = Some _; _ }) -> "indet"
  | Ok (_, _, { own_gaps = _ :: _; _ }) -> "ok partial"
  | Ok (_, _, { via = _ :: _; _ }) -> "ok relies"
  | Ok _ -> "ok complete"
  | Bad _ | Open (true, _) -> "bad"
  | Open (false, _) -> "open"
  | Unknown -> ""
;;

(* complete, or what is missing here and in what it uses *)
let health_lines t =
  (if List.is_empty t.marks && List.is_empty t.own_gaps && List.is_empty t.via
   then [ "✓ complete: it and everything it uses" ]
   else [])
  @ List.map t.own_gaps ~f:(fun g -> "◐ " ^ g)
  @
  match t.via with
  | [] -> []
  | vs -> [ "◌ uses incomplete " ^ String.concat ~sep:", " vs ]
;;

let status_text = function
  | Ok (v, own, t) ->
    ": " ^ t.ty ^ "\n= " ^ Model.short_show v
    ^ (match own with
       | [] -> ""
       | own -> "\nopen on its own (" ^ String.concat ~sep:", " own ^ "): wired by its container")
    ^ String.concat (List.map t.marks ~f:(fun m -> "\n⚠ " ^ m))
    ^ (match t.marks, t.indet with
       | [], Some why -> "\n◌ indeterminate: " ^ why
       | _ -> "")
    ^ String.concat (List.map (health_lines t) ~f:(fun l -> "\n" ^ l))
    ^ String.concat (List.map t.aliases ~f:(fun l -> "\n" ^ l))
  | Bad s -> "⚠ " ^ s
  | Open (typo, why) -> String.concat ~sep:"\n" (List.map why ~f:(fun s -> (if typo then "⚠ " else "◌ open: ") ^ s))
  | Unknown -> ""
;;

let status_view ~inject (m : Model.t) st p =
  match st with
  | Ok (v, _, t) ->
    div
      ("status " ^ status_class st)
      ([ div
           "typeline"
           [ span "tcolon" ": "; span "tytext" t.ty ]
       ; div "" [ text "= "; Xref.view ~inject m ~style:Xref.Summary ~n:80 ~at:("status:" ^ Model.path_key p) v ]
       ]
       @ List.map t.marks ~f:(fun mk -> div "markline" [ text ("⚠ " ^ mk) ])
       @ (match t.marks, t.indet with
          | [], Some why -> [ div "indetline" [ text ("◌ indeterminate: " ^ why) ] ]
          | _ -> [])
       @ List.map (health_lines t) ~f:(fun l -> div "healthline" [ text l ])
       @ List.map t.aliases ~f:(fun l -> div "aliasline" [ text l ]))
  | Unknown -> div "status" []
  | st -> div ("status " ^ status_class st) (List.map (String.split_lines (status_text st)) ~f:(fun l -> div "" [ text l ]))
;;

(* p32: if the term is a test, its result and failing checks; and the tests
   that use it (each opens on click) *)
let test_lines ~inject (c : ctx) p =
  let own =
    match Testcache.test_at c.wh p with
    | None -> []
    | Some t ->
      div
        ("testline " ^ Testcache.outcome_cls t.result.outcome)
        [ Testcache.glyph_span t.result.outcome; text (" test: " ^ Testres.show t.result) ]
      :: List.filter_map t.checks ~f:(fun (k : Testing.check) ->
        match k.ok, k.expected with
        | Some true, _ -> None
        | Some false, Some e ->
          Some (div "testcheck t-fail" [ text (sprintf "✗ %s — got %s, expected %s" k.label k.actual e) ])
        | Some false, None -> Some (div "testcheck t-fail" [ text ("✗ " ^ k.label ^ " — was false") ])
        | None, _ ->
          Some
            (div "testcheck t-indeterminate" [ text ("? " ^ k.label ^ " — " ^ Option.value k.why ~default:"undecided") ]))
  in
  let by =
    match Testcache.tested_by c.wh p with
    | [] -> []
    | ts ->
      [ div
          "testedby"
          (span "dim" "⊙ tested by "
           :: List.concat_map ts ~f:(fun (tp, o) ->
             [ Vdom.Node.span
                 ~attrs:[ cls ("act tby " ^ Testcache.outcome_cls o); Vdom.Attr.on_click (fun _ -> inject (Model.Focus (Some tp))) ]
                 [ text (Model.path_key tp ^ " " ^ Testres.glyph o) ]
             ; text " "
             ]))
      ]
  in
  if List.is_empty own && List.is_empty by then Vdom.Node.none else div "tests" (own @ by)
;;

(* p31: the names a term needs from outside its directory, each with what it
   reaches and where it is wired, and a box to wire it (a path from the root;
   empty unwires). A name found by looking down is not listed. *)
let wiring_view ~inject (c : ctx) p =
  match Model.item_at c.draft p with
  | Some (Working.Text s) ->
    let dt = List.drop_last_exn p in
    let names =
      List.filter (Refactor.free_names s) ~f:(fun y ->
        not (Refactor.exists c.draft (dt @ String.split y ~on:'/')))
    in
    if List.is_empty names || List.is_empty dt
    then Vdom.Node.none
    else
      div
        "wiring"
        (span "wiringhead" "wiring"
         :: List.map names ~f:(fun y ->
           let reach, where =
             match Refactor.means c.draft dt y, Refactor.first_wire c.draft dt y with
             | Some (full, _), Some h -> Refactor.path_str full, " (wired in " ^ (if List.is_empty h.a then "/" else Refactor.path_str h.a ^ "/") ^ ")"
             | None, Some h when String.is_empty h.z -> "a clash", " (in " ^ (if List.is_empty h.a then "/" else Refactor.path_str h.a ^ "/") ^ ")"
             | _, Some h -> "open", " (wired in " ^ (if List.is_empty h.a then "/" else Refactor.path_str h.a ^ "/") ^ ")"
             | _, None -> "open", ""
           in
           div
             "wirerow"
             [ span "wname" y
             ; span "dim" " → "
             ; span (if String.equal reach "open" || String.equal reach "a clash" then "wreach open" else "wreach") reach
             ; span "dim" where
             ; Vdom.Node.input
                 ~attrs:
                   [ cls "wirebox"
                   ; Vdom.Attr.placeholder "wire to… (a path from the root; empty resets)"
                   ; Vdom.Attr.on_change (fun _ v -> inject (Model.Wire_name (p, y, v)))
                   ]
                 ()
             ]))
  | _ -> Vdom.Node.none
;;

(* change against the head: +, ~ or nothing *)
let mark (c : ctx) p (it : Working.item) =
  match Model.item_at c.head_draft p, it with
  | None, _ -> Some ("add", "+", "new since the head")
  | Some (Working.Text old), Working.Text s when not (String.equal old s) ->
    Some ("chg", "~", "changed; at the head:\n" ^ old)
  | Some (Working.Dir _), Working.Text _ | Some (Working.Text _), Working.Dir _ ->
    Some ("chg", "~", "changed kind")
  | _ -> None
;;

(* A conflict term: its sides and base, how far up the pipeline it stays a
   conflict, and the ways out: take a side, or edit it as marker text. *)
let conflict_view ~inject (m : Model.t) ~(c : ctx) ~editable ~wname p (cf : Store.conflict) =
  let text_of = function
    | Some h ->
      (match Model.get h with
       | Some (Store.Text s) -> s
       | _ -> "#" ^ String.prefix h 8)
    | None -> ""
  in
  let levels =
    div
      "cflevels"
      (span "dim" "conflict at "
       :: List.mapi Model.levels ~f:(fun i l ->
         let state =
           match Option.bind (Model.term_at_level l c.wh p) ~f:Model.get with
           | Some (Store.Conflict _) -> `Conflict
           | Some (Store.Failure _) -> `Blocked
           | Some o when Model.is_conflict_hole o -> `Hole
           | _ -> `Agrees
         in
         let k, sym, title =
           match state with
           | `Conflict -> "on", " ✗", "the sides still differ here"
           | `Blocked -> "blocked", " –", "not built: the conflict below stops it"
           | `Hole -> "hole", " ◌", "a typed hole holding every side: the rest of the tree runs around it"
           | `Agrees -> "off", " ✓", "the sides agree here: resolved at this level"
         in
         Vdom.Node.span
           ~attrs:
             [ cls ("cfl " ^ k ^ " " ^ Model.level_cls i ^ if Model.is_branch i then " branch" else "")
             ; Vdom.Attr.title (if Model.is_branch i then title ^ " (" ^ Model.branch_title ^ ")" else title)
             ]
           [ text (List.nth_exn Model.level_names i ^ sym) ]))
  in
  let key = Model.marker_key m p in
  let body =
    match List.Assoc.find m.markers key ~equal:String.equal with
    | Some raw when editable ->
      [ Vdom.Node.textarea
          ~key:("markers:" ^ key)
          ~attrs:
            [ cls "buffer markers"
            ; Vdom.Attr.create "rows" (Int.to_string (Int.max 12 (List.length (String.split_lines raw) + 1)))
            ; Vdom.Attr.create "spellcheck" "false"
            ; Vdom.Attr.value_prop raw
            ; Vdom.Attr.on_input (fun _ v -> inject (Model.Set_markers (p, v)))
            ]
          []
      ; Vdom.Node.span
          ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Leave_markers p)) ]
          [ text "◫ structured view" ]
      ]
    | _ ->
      let add_labels, rem_labels = Model.conflict_labels c.wh p cf in
      let lbl ls i d = match List.nth ls i with Some l when not (String.is_empty l) -> l | _ -> d in
      let side i t =
        let removed = Option.is_none t in
        div
          ("cfside" ^ if removed then " removed" else "")
          [ div
              "cfhead"
              [ span "cflabel" (lbl add_labels i (sprintf "side %d" (i + 1)) ^ if removed then " · removed" else "")
              ; (if editable
                 then
                   Vdom.Node.span
                     ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Take_side (p, t))) ]
                     [ text (if removed then "take this (remove the name)" else "take this") ]
                 else text "")
              ]
          ; Vdom.Node.pre ~attrs:[ cls "cfpre" ] [ text (if removed then "∅" else text_of t) ]
          ]
      in
      let base i t =
        div
          "cfside base"
          [ div "cfhead" [ span "cflabel" (lbl rem_labels i "base" ^ if Option.is_none t then " · absent" else "") ]
          ; Vdom.Node.pre ~attrs:[ cls "cfpre" ] [ text (text_of t) ]
          ]
      in
      List.mapi cf.adds ~f:side
      @ List.mapi cf.removes ~f:base
      @
      if editable
      then
        [ Vdom.Node.span
            ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Edit_markers p)) ]
            [ text "✎ edit as text (conflict markers)" ]
        ]
      else []
  in
  Vdom.Node.div
    ~attrs:[ cls "editor conflict" ]
    ([ div
         "edhead"
         [ span "edpath" (Model.path_key p)
         ; span "dim" ("  in " ^ wname)
         ; span "cfbadge" " conflict"
         ]
     ; levels
     ]
     @ body
     @ [ status_view ~inject m (status_of c p) p
         ; test_lines ~inject c p ])
;;

(* [at]: the working draft is edited; the head or a commit is history,
   shown read-only (and its status is the status it had then) *)
(* [history]: whether this window shows the name's history card (hidden per window) *)
let view ~inject (m : Model.t) ?(at = Model.Working) ?(level = 0) ?(history = true) ~tree p =
  match Model.find m tree with
  | None -> div "editor missing" [ span "dim" "this working tree was deleted" ]
  | Some w ->
    let editable = Model.equal_at at Model.Working in
    let c =
      if editable
      then ctx_of w
      else (
        let root = Option.value (Model.root_at m tree at) ~default:w.head in
        { wh = root
        ; head_draft = Working.draft_of ~base:(Some w.base) (Model.st ()) w.base
        ; draft = Working.draft_of ~base:(Some root) (Model.st ()) root
        })
    in
    let key = tree ^ ":" ^ Model.at_label at ^ ":" ^ Model.path_key p in
    (match Model.item_at c.draft p with
     | Some (Working.Text _) when level <> 0 ->
       let card =
         if history
         then Detail.name_card ~inject m p
         else
           Vdom.Node.span
             ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.History true)) ]
             [ text "▸ history over commits" ]
       in
       (* past the text, the term is what the pipeline made of it: shown, not edited *)
       let printed =
         match Model.term_at_level (Model.level_of_index level) c.wh p with
         | Some h -> Tdiff.printed h
         | None -> "(not built at this level)"
       in
       Vdom.Node.div
         ~attrs:[ cls "editor" ]
         [ div
             "edhead"
             [ span "edpath" (Model.path_key p)
             ; span "dim" ("  in " ^ w.name ^ "  at " ^ List.nth_exn Model.level_names level ^ " (switch to text to edit)")
             ]
         ; Vdom.Node.pre ~attrs:[ cls "buffer readonly printed" ] [ text printed ]
         ; status_view ~inject m (status_of c p) p
         ; test_lines ~inject c p
         ; card
         ]
     | Some (Working.Text s) ->
       let lines = List.length (String.split_lines s) + 1 in
       let current = String.equal tree m.current && editable in
       Vdom.Node.div
         ~attrs:[ cls "editor" ]
         [ div
             "edhead"
             [ span "edpath" (Model.path_key p)
             ; span "dim" ("  in " ^ w.name)
             ; (match mark c p (Working.Text s) with
                | Some (k, sym, title) ->
                  Vdom.Node.span ~attrs:[ cls ("mark " ^ k); Vdom.Attr.title title ] [ text (" " ^ sym) ]
                | None -> text "")
             ]
         ; Vdom.Node.textarea
             ~key
             ~attrs:
               ((if editable then [] else [ Vdom.Attr.create "readonly" "" ])
               @ [ cls ("buffer" ^ if editable then "" else " readonly")
               ; Vdom.Attr.create "rows" (Int.to_string (Int.max 12 lines))
               ; Vdom.Attr.create "spellcheck" "false"
               ; Vdom.Attr.placeholder "an expression, e.g. \\n. n + 1"
               ; Vdom.Attr.value_prop s
               ; Vdom.Attr.on_input (fun _ v ->
                   if current then inject (Model.Set_text (p, v)) else Effect.Ignore)
               ; on_mod_enter (fun () -> inject Model.Commit)
               ])
             []
         ; status_view ~inject m (status_of c p) p
         ; test_lines ~inject c p
         ; (if current then wiring_view ~inject c p else Vdom.Node.none)
         ; (if history
            then Detail.name_card ~inject m p
            else
              Vdom.Node.span
                ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.History true)) ]
                [ text "▸ history over commits" ])
         ]
     | Some (Working.Dir _) ->
       div "editor" [ span "dim" (Model.path_key p ^ "/ is a directory") ]
     | Some (Working.Sealed (Namespace.Term h)) ->
       (match Model.get h with
        | Some (Store.Conflict (_, cf)) ->
          conflict_view ~inject m ~c ~editable:(editable && String.equal tree m.current) ~wname:w.name p cf
        | _ ->
          div
            "editor missing"
            [ div "edhead" [ span "edpath" (Model.path_key p); span "dim" ("  in " ^ w.name) ]
            ; div "dim" [ text ("not fetched: #" ^ String.prefix h 8 ^ " (install to fetch it)") ]
            ])
     | Some (Working.Sealed (Namespace.Graft g)) ->
       let label = Option.value (Model.version_label g) ~default:("#" ^ String.prefix g 8) in
       div
         "editor"
         [ div "edhead" [ span "edpath" (Model.path_key p ^ "/"); span "dim" ("  ⇢ " ^ label ^ ", pinned") ]
         ; Vdom.Node.span
             ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Open_graft p)) ]
             [ text "◳ edit it (your edits become a patch on this version)" ]
         ]
     | Some (Working.Sealed _) ->
       div "editor missing" [ span "dim" (Model.path_key p ^ "/ is not fetched") ]
     | Some (Working.Wires _) | None ->
       let at_head = Model.item_at c.head_draft p in
       div
         "editor missing"
         ([ div "edhead" [ span "edpath" (Model.path_key p); span "dim" ("  in " ^ w.name) ]
          ; div "dim" [ text "not in the draft (removed, or renamed elsewhere)" ]
          ]
          @
          match at_head with
          | Some _ when String.equal tree m.current ->
            [ Vdom.Node.span
                ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Restore p)) ]
                [ text "restore it from the head" ]
            ]
          | _ -> []))
;;
