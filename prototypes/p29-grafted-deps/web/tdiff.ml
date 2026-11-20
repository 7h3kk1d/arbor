(* Token diffs of two printed terms, for highlighting what changed.

   A term is printed at its level (source text, a cst or syntax tree as an
   indented S-expression, a named / linked / value term as printed) and cut
   into tokens: identifier runs, number runs, whitespace runs, and single
   punctuation characters. A longest-common-subsequence over the tokens
   gives what was kept, removed and added. On a tree level the tokens are
   the tree's own brackets and node names, so the highlight follows the
   structure; on text it follows the characters the author typed. *)
open! Core
open! Bonsai_web
open P29_substrate

type op =
  | Same
  | Add
  | Del

let is_word c = Char.is_alphanum c || Char.equal c '_' || Char.equal c '\'' || Char.equal c '/'

let tokenize (s : string) : string list =
  let n = String.length s in
  let out = ref [] in
  let i = ref 0 in
  while !i < n do
    let c = s.[!i] in
    let start = !i in
    let run p =
      while !i < n && p s.[!i] do
        incr i
      done
    in
    if Char.is_whitespace c
    then run Char.is_whitespace
    else if is_word c
    then run is_word
    else incr i;
    out := String.sub s ~pos:start ~len:(!i - start) :: !out
  done;
  List.rev !out
;;

(* LCS by dynamic programming; the inputs are small (a term's printed form) *)
let diff (a : string list) (b : string list) : (op * string) list =
  let a = Array.of_list a in
  let b = Array.of_list b in
  let n = Array.length a in
  let m = Array.length b in
  if n * m > 250_000
  then List.map (Array.to_list a) ~f:(fun t -> Del, t) @ List.map (Array.to_list b) ~f:(fun t -> Add, t)
  else (
    let t = Array.make_matrix ~dimx:(n + 1) ~dimy:(m + 1) 0 in
    for i = n - 1 downto 0 do
      for j = m - 1 downto 0 do
        t.(i).(j)
        <- (if String.equal a.(i) b.(j)
            then t.(i + 1).(j + 1) + 1
            else Int.max t.(i + 1).(j) t.(i).(j + 1))
      done
    done;
    let rec go i j acc =
      if i < n && j < m && String.equal a.(i) b.(j)
      then go (i + 1) (j + 1) ((Same, a.(i)) :: acc)
      else if i < n && (j = m || t.(i + 1).(j) >= t.(i).(j + 1))
      then go (i + 1) j ((Del, a.(i)) :: acc)
      else if j < m
      then go i (j + 1) ((Add, b.(j)) :: acc)
      else List.rev acc
    in
    go 0 0 [])
;;

(* The printed form a diff works on: the same text a cell shows in full. *)
let printed h =
  match Model.get h with
  | Some (Store.Text s) -> s
  | Some (Store.Failure (_, msg)) -> "⚠ " ^ msg
  | Some ((Store.Cst _ | Store.Stree _) as o) -> Store.show_obj_tree o
  | Some o -> Store.show_obj o
  | None -> "?"
;;

let is_ws t = String.for_all t ~f:Char.is_whitespace

(* Diff ignoring whitespace: compare the non-whitespace tokens, then lay the
   result out with the new side's whitespace. Used for every level but text,
   where line breaks and indentation come from the printer, not the term. *)
let diff_ignoring_ws a b =
  let ops = diff (List.filter a ~f:(fun t -> not (is_ws t))) (List.filter b ~f:(fun t -> not (is_ws t))) in
  let rest = ref b in
  let flush_ws () =
    let rec go acc =
      match !rest with
      | t :: tl when is_ws t ->
        rest := tl;
        go ((Same, t) :: acc)
      | _ -> List.rev acc
    in
    go []
  in
  let step_b () =
    match !rest with
    | _ :: tl -> rest := tl
    | [] -> ()
  in
  let out =
    List.concat_map ops ~f:(fun (op, t) ->
      match op with
      | Del -> [ Del, t; Same, " " ]
      | Same | Add ->
        let ws = flush_ws () in
        step_b ();
        ws @ [ op, t ])
  in
  out @ flush_ws ()
;;

let ops_between before after =
  let a = tokenize (printed before) in
  let b = tokenize (printed after) in
  match Model.get after with
  | Some (Store.Text _) -> diff a b
  | _ -> diff_ignoring_ws a b
;;

(* Render: kept tokens plain, added ones marked, removed ones struck, cut
   after [max_lines] lines. [side] keeps only one side's tokens. *)
let render ?(max_lines = 10) ?side ops =
  let keep (op, _) =
    match side, op with
    | Some `Before, Add | Some `After, Del -> false
    | _ -> true
  in
  let lines = ref 1 in
  let cut = ref false in
  let nodes =
    List.filter_map (List.filter ops ~f:keep) ~f:(fun (op, tok) ->
      if !cut
      then None
      else (
        lines := !lines + String.count tok ~f:(Char.equal '\n');
        let tok =
          if !lines > max_lines
          then (
            cut := true;
            (* keep what precedes the line break that went over *)
            match String.lsplit2 tok ~on:'\n' with
            | Some (pre, _) -> pre
            | None -> tok)
          else tok
        in
        let c =
          match op with
          | Same -> "tk"
          | Add -> "tk tadd"
          | Del -> "tk tdel"
        in
        (* whitespace-only changes still need to be seen *)
        let shown =
          match op with
          | Same -> tok
          | Add | Del ->
            if String.for_all tok ~f:Char.is_whitespace
            then String.concat_map tok ~f:(function '\n' -> "⏎\n" | ' ' -> "·" | '\t' -> "⇥" | c -> String.of_char c)
            else tok
        in
        Some (Vdom.Node.span ~attrs:[ Vdom.Attr.class_ c ] [ Vdom.Node.text shown ])))
  in
  Vdom.Node.span
    ~attrs:[ Vdom.Attr.class_ "tdiff" ]
    (nodes @ if !cut then [ Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "tk" ] [ Vdom.Node.text "\n…" ] ] else [])
;;

(* a whole term shown as added or removed *)
let whole op h = render [ op, printed h ]
