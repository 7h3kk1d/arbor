(* Conflict markers: a conflict term written out as text, so it can be edited
   in an ordinary buffer, and read back. The conflict object is what is
   stored; markers are only an editing affordance (as in jj, which writes
   them into the working copy and parses them back on snapshot).

     <<<<<<< conflict: edit the sides, or delete the markers to resolve
     +++++++ side 1
     \n. n + 2
     +++++++ side 2 (removed)
     ------- base
     \n. n + 1
     >>>>>>>

   "+++++++" sections are the sum's adds, "-------" its removes (the base). A
   side whose header says "(removed)" is absent. Parsing fails unless the
   whole buffer is one marker block with one more add than remove; anything
   else is ordinary text. *)
open! Core
open P31_substrate

let opening = "<<<<<<< conflict: edit the sides, or delete the markers to resolve"
let closing = ">>>>>>>"

let render ?labels st (c : Store.conflict) =
  let label_add i =
    match labels with
    | Some (adds, _) -> (match List.nth adds i with Some l when not (String.is_empty l) -> l | _ -> sprintf "side %d" (i + 1))
    | None -> sprintf "side %d" (i + 1)
  in
  let label_rem i =
    match labels with
    | Some (_, rems) -> (match List.nth rems i with Some l when not (String.is_empty l) -> l | _ -> "base")
    | None -> if List.length c.removes = 1 then "base" else sprintf "base %d" (i + 1)
  in
  let body = function
    | Some h ->
      (match Store.get st h with
       | Some (Store.Text s) -> [ s ]
       | _ -> [ "(#" ^ String.prefix h 8 ^ ": not text)" ])
    | None -> []
  in
  let section sign label t =
    ((sign ^ " " ^ label) ^ if Option.is_none t then " (removed)" else "") :: body t
  in
  String.concat
    ~sep:"\n"
    ([ opening ]
     @ List.concat (List.mapi c.adds ~f:(fun i t -> section "+++++++" (label_add i) t))
     @ List.concat (List.mapi c.removes ~f:(fun i t -> section "-------" (label_rem i) t))
     @ [ closing ])
;;

let parse st (s : string) : Store.conflict option =
  match String.split_lines (String.rstrip s) with
  | first :: rest when String.is_prefix first ~prefix:"<<<<<<<" ->
    (match List.rev rest with
     | last :: rbody when String.is_prefix last ~prefix:">>>>>>>" ->
       let body = List.rev rbody in
       (* sections: (is_add, removed, lines) *)
       let rec go acc cur = function
         | [] -> Some (List.rev (Option.to_list cur @ acc))
         | l :: rest when String.is_prefix l ~prefix:"+++++++" || String.is_prefix l ~prefix:"-------" ->
           let sec = String.is_prefix l ~prefix:"+++++++", String.is_suffix (String.rstrip l) ~suffix:"(removed)", [] in
           go (Option.to_list cur @ acc) (Some sec) rest
         | l :: rest ->
           (match cur with
            | Some (a, r, ls) -> go acc (Some (a, r, ls @ [ l ])) rest
            | None -> if String.is_empty (String.strip l) then go acc None rest else None)
       in
       (match go [] None body with
        | None -> None
        | Some secs ->
          let term (_, removed, ls) =
            if removed then None else Some (Store.put st (Store.Text (String.concat ~sep:"\n" ls)))
          in
          let adds = List.filter_map secs ~f:(fun ((a, _, _) as s) -> Option.some_if a (term s)) in
          let removes = List.filter_map secs ~f:(fun ((a, _, _) as s) -> Option.some_if (not a) (term s)) in
          if List.length adds = List.length removes + 1 && List.length adds >= 2
          then Some { Store.adds; removes }
          else None)
     | _ -> None)
  | _ -> None
;;
