(* p32: the test explorer and report.

   Every test of the tree at the cursor, grouped by directory with a roll-up
   on each directory, then the report of the focused test:

   - each row: its outcome, its path, how many checks held, whether its
     result was rerun for this commit or reused from the commit before (the
     same typed hash: nothing it uses changed), and a dot per commit of its
     history;
   - the report: each check quoted from the text, a failing one's actual and
     expected side by side, where it last broke, and what it uses.

   Clicking a test focuses it (and opens its term beside); clicking a dot or
   "broke at" moves the scope's cursor to that commit. *)
open! Core
open! Bonsai_web
open P37_substrate
open Ui

let path_key = Model.path_key

let reuse_badge root (t : Testing.test) =
  match Testcache.parent root with
  | None -> text ""
  | Some base ->
    (match Testing.reuse (Model.st ()) ~base root t.path with
     | Testing.Reused ->
       Vdom.Node.span
         ~attrs:[ cls "treuse reused"; Vdom.Attr.title "reused: nothing it uses changed since the commit before, so its result was not computed again" ]
         [ text "reused" ]
     | Testing.Rerun ->
       Vdom.Node.span
         ~attrs:[ cls "treuse rerun"; Vdom.Attr.title "rerun: it, or something it uses, changed in this commit" ]
         [ text "rerun" ]
     | Testing.New ->
       Vdom.Node.span ~attrs:[ cls "treuse new"; Vdom.Attr.title "new in this commit" ] [ text "new" ])
;;

(* one dot per commit of the root's history, oldest first *)
let history_dots ~inject root (t : Testing.test) =
  let ms = Testing.history (Model.st ()) root t.path in
  div
    "thist"
    (List.map ms ~f:(fun (mo : Testing.moment) ->
       let c, g =
         match mo.outcome with
         | Some o -> Testcache.outcome_cls o, Testres.glyph o
         | None -> "t-none", "·"
       in
       Vdom.Node.span
         ~attrs:
           [ cls ("tdot " ^ c ^ if String.equal mo.commit root then " here" else "")
           ; Vdom.Attr.title
               (mo.msg
                ^ "\n"
                ^ (match mo.outcome with
                   | Some o -> Testres.outcome_name o
                   | None -> "no test here")
                ^ "\nclick: move the cursor here")
           ; Vdom.Attr.on_click (fun ev ->
               Js_of_ocaml.Dom_html.stopPropagation ev;
               move_cursor ~inject (Model.Cursor (Some mo.commit)))
           ]
         [ text g ]))
;;

let test_row ~inject (m : Model.t) root (t : Testing.test) =
  let on = Model.focused m t.path in
  let held = List.count t.result.checks ~f:Testres.passed in
  let n = List.length t.result.checks in
  Vdom.Node.div
    ~key:("t:" ^ path_key t.path)
    ~attrs:
      [ cls ("trow" ^ if on then " on" else "")
      ; Vdom.Attr.on_click (fun _ -> inject (Model.Pick_test t.path))
      ]
    [ Testcache.glyph_span t.result.outcome
    ; span "tpath" (List.last_exn t.path)
    ; span "tcount" (if n = 0 then "" else sprintf "%d/%d" held n)
    ; reuse_badge root t
    ; history_dots ~inject root t
    ]
;;

let counts_view (c : Testing.counts) =
  div
    "tcounts"
    (List.filter_map
       [ c.pass, "t-pass", "✓"; c.fail, "t-fail", "✗"; c.indeterminate, "t-indeterminate", "?"; c.broken, "t-broken", "⚠" ]
       ~f:(fun (k, cl, g) -> if k = 0 then None else Some (span ("tc " ^ cl) (sprintf "%d%s" k g))))
;;

(* the checks of a test, failing ones with actual and expected side by side *)
let check_view (c : Testing.check) =
  let k, g =
    match c.ok with
    | Some true -> "t-pass", "✓"
    | Some false -> "t-fail", "✗"
    | None -> "t-indeterminate", "?"
  in
  div
    ("tcheck " ^ k)
    ([ div
         "tcheckhead"
         [ span ("tglyph " ^ k) g
         ; Vdom.Node.code ~attrs:[ cls "tlabel" ] [ text c.label ]
         ; (match c.in_ with
            | Some p -> span "dim" ("  in " ^ p)
            | None -> text "")
         ]
     ]
     @
     match c.ok, c.expected with
     | Some false, Some e ->
       [ div
           "tsides"
           [ div "tside" [ span "tsidehead" "got"; Vdom.Node.pre [ text c.actual ] ]
           ; div "tside" [ span "tsidehead" "expected"; Vdom.Node.pre [ text e ] ]
           ]
       ]
     | Some false, None -> [ div "tnote" [ text "was false" ] ]
     | None, _ -> [ div "tnote" [ text ("undecided: " ^ Option.value c.why ~default:"?") ] ]
     | _ -> [])
;;

let report ~inject root (t : Testing.test) =
  let ms = Testing.history (Model.st ()) root t.path in
  let uses =
    let wired = Translate.flatten (Model.st ()) (Translate.at (Model.st ()) Store.L_wired root) in
    match List.Assoc.find wired t.path ~equal:(List.equal String.equal) with
    | None -> []
    | Some w ->
      let r = Testing.reach (Model.st ()) w in
      (* one object can sit at several paths (the same base in two grafts):
         name each by its shortest *)
      List.filter_map r ~f:(fun h ->
        List.filter wired ~f:(fun (p, h') -> String.equal h h' && not (List.equal String.equal p t.path))
        |> List.map ~f:fst
        |> List.min_elt ~compare:(fun a b -> Int.compare (List.length a) (List.length b)))
      |> List.sort ~compare:(List.compare String.compare)
  in
  div
    "treport"
    ([ div
         "treporthead"
         [ Testcache.glyph_span t.result.outcome
         ; span "tpath" (path_key t.path)
         ; span "dim" ("  " ^ Testres.show t.result)
         ; Vdom.Node.span
             ~attrs:[ cls "act topen"; Vdom.Attr.title "open the test's term in an editor"; Vdom.Attr.on_click (fun _ -> inject (Model.Focus (Some t.path))) ]
             [ text "open ↗" ]
         ]
     ]
     @ List.map t.checks ~f:check_view
     @ (match Testing.broke_at ms with
        | Some mo ->
          [ div
              "tbroke"
              [ text "broke at "
              ; Vdom.Node.span
                  ~attrs:
                    [ cls "act"
                    ; Vdom.Attr.title "move the cursor to that commit"
                    ; Vdom.Attr.on_click (fun _ -> move_cursor ~inject (Model.Cursor (Some mo.commit)))
                    ]
                  [ text (sprintf "%S" mo.msg) ]
              ; span "dim" (" #" ^ String.prefix mo.commit 6)
              ]
          ]
        | None -> [])
     @
     match uses with
     | [] -> [ div "tuses dim" [ text "uses nothing else in this tree" ] ]
     | us ->
       [ div
           "tuses"
           (span "dim" "uses "
            :: List.concat_map us ~f:(fun p ->
              [ Vdom.Node.span
                  ~attrs:[ cls "act tuse"; Vdom.Attr.on_click (fun _ -> inject (Model.Focus (Some p))) ]
                  [ text (path_key p) ]
              ; text " "
              ]))
       ])
;;

let view ~inject (m : Model.t) =
  let root = Model.cursor_root m in
  let tests = Testcache.results root in
  let dirs =
    List.dedup_and_sort
      ~compare:(List.compare String.compare)
      (List.map tests ~f:(fun t -> List.drop_last_exn t.path))
  in
  let reruns =
    match Testcache.parent root with
    | None -> None
    | Some base ->
      let k r = List.count tests ~f:(fun t -> Poly.equal (Testing.reuse (Model.st ()) ~base root t.path) r) in
      Some (k Testing.Rerun, k Testing.Reused, k Testing.New)
  in
  let head =
    div
      "tshead"
      ([ span "tstitle" "tests"; counts_view (Testing.rollup tests []) ]
       @ (match reruns with
          | Some (r, u, n) ->
            [ span
                "dim"
                (sprintf
                   " · against the commit before: %d rerun, %d reused%s"
                   r
                   u
                   (if n = 0 then "" else sprintf ", %d new" n))
            ]
          | None -> [])
       @ [ (if Testing.gate tests then span "tgate open" "release gate: open" else span "tgate shut" "release gate: shut") ])
  in
  let group dir =
    let here = List.filter tests ~f:(fun t -> List.equal String.equal (List.drop_last_exn t.path) dir) in
    div
      "tgroup"
      (div
         "tdir"
         [ span "tdirname" (if List.is_empty dir then "/" else path_key dir ^ "/"); counts_view (Testing.rollup tests dir) ]
       :: List.map here ~f:(test_row ~inject m root))
  in
  let focused =
    match m.focus with
    | Some p -> List.find tests ~f:(fun t -> List.equal String.equal t.path p)
    | None -> None
  in
  div
    "testsview"
    ([ head ]
     @ (if List.is_empty tests
        then
          [ div
              "dim tempty"
              [ text "no tests in this tree. A test is any term of type Test or [Test]: write expect a == b, or expect e for a Bool." ]
          ]
        else List.map dirs ~f:group)
     @
     match focused with
     | Some t -> [ report ~inject root t ]
     | None ->
       if List.is_empty tests then [] else [ div "dim tpick" [ text "pick a test to see its report" ] ])
;;
