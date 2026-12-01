(* print, for a checkout's head: each term's path, typed hash, value hash
   and value, one per line; diff the native and js_of_ocaml outputs *)
module S = P38_substrate
let () =
  let root = Sys.argv.(1) in
  match S.Disk.load_state root with
  | None -> prerr_endline "not a checkout"; exit 2
  | Some s ->
    let st, refused = S.Disk.load_store root in
    Printf.printf "refused %d\n" refused;
    let typed = S.Translate.flatten st (S.Translate.at st S.Store.L_typed s.S.Disk.head) in
    let value = S.Translate.flatten st (S.Translate.at st S.Store.L_value s.S.Disk.head) in
    List.iter
      (fun (p, th) ->
        let vh = Option.value (List.assoc_opt p value) ~default:"-" in
        let v = match S.Store.get st vh with Some (S.Store.Value v) -> S.Value.show v | Some o -> S.Store.show_obj o | None -> "?" in
        Printf.printf "%s %s %s %s\n" (String.concat "/" p) (String.sub th 0 16) (if vh = "-" then "-" else String.sub vh 0 16) v)
      typed
