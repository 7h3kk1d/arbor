(* gnome-dig: read what a compiled app wrote to its memory (Towasm's host bridge) back into
   values, guided by the value's type: the view as the host's Node, the subscriptions as Subs.
   A message, or a function, comes back as a foreign value (the module's own reference, and
   for a function of {} the type of what it returns), which the host only ever passes back. *)

type reader = {
  slot : int -> float;        (* the f64 at a byte offset *)
  byte : int -> int;          (* the byte at an offset *)
  handle : int -> Obj.t;      (* the k-th handle written *)
}

(* what a foreign value holds: the module's reference, and the result type of a function of {} *)
type foreign = { r : Obj.t; unit_result : Ty.t option }

let foreign (v : Value.t) : foreign option =
  match v with Value.Foreign o -> Some (Obj.obj o : foreign) | _ -> None

(* A plan per type, made once: reading a value is then a walk of the stream with no type work
   (normalising, expanding declarations and printing types per value cost more than the module's
   whole view). Plans are kept by type, for one message type (reset when it changes). *)
type state = { rd : reader; mutable pos : int }

let plans : (string, (state -> Value.t) ref) Hashtbl.t = Hashtbl.create 32
let plans_for = ref ""

let next st = let x = st.rd.slot st.pos in st.pos <- st.pos + 8; x

let rec plan (cx : Towasm.cx) (msg : Ty.t) (t : Ty.t) : state -> Value.t =
  let key = Towasm.type_key cx t in
  match Hashtbl.find_opt plans key with
  | Some r -> (fun st -> !r st)
  | None ->
    let r = ref (fun _ -> failwith "decode: a plan used while it was being made") in
    Hashtbl.replace plans key r;
    let p : state -> Value.t =
      if Towasm.is_msg cx (Some msg) t then
        (fun st -> let k = int_of_float (next st) in Value.Foreign (Obj.repr { r = st.rd.handle k; unit_result = None }))
      else
        match Towasm.norm cx t with
        | Ty.Nat -> (fun st -> Value.Nat (int_of_float (next st)))
        | Ty.Bool -> (fun st -> Value.Bool (next st <> 0.))
        | Ty.Float -> (fun st -> Value.Float (next st))
        | Ty.Text ->
          (fun st ->
            let n = int_of_float (next st) in
            let at = st.pos in
            let s = String.init n (fun k -> Char.chr (st.rd.byte (at + k))) in
            st.pos <- st.pos + ((n + 7) land (-8));
            Value.Text s)
        | Ty.Record [] -> (fun _ -> Value.Record [])
        | Ty.Arrow (a, b) ->
          let unit_result = (match Towasm.norm cx a with Ty.Record [] -> Some b | _ -> None) in
          (fun st -> let k = int_of_float (next st) in Value.Foreign (Obj.repr { r = st.rd.handle k; unit_result }))
        | Ty.List el ->
          let pe = plan cx msg el in
          (fun st ->
            let n = int_of_float (next st) in
            let acc = ref [] in
            for _ = 1 to n do acc := pe st :: !acc done;
            Value.List (List.rev !acc))
        | Ty.Record fs ->
          let ps = List.map (fun (l, a) -> (l, plan cx msg a)) fs in
          (fun st -> Value.Record (List.map (fun (l, p) -> (l, p st)) ps))
        | Ty.Data (Ty.HRef h, _) as t ->
          let _, cs = (match Towasm.decl cx h with Some d -> d | None -> failwith "decode: not a declared type") in
          let inst = (match Check.expose cx.cctx t with Ty.Variant v -> v | _ -> []) in
          let ctors =
            Array.of_list
              (List.map
                 (fun (l, fts) ->
                   let ifs = (match List.assoc_opt l inst with Some p -> (match Towasm.norm cx p with Ty.Record fs -> fs | _ -> []) | None -> []) in
                   let fields = List.mapi (fun j _ ->
                       let lab = "_" ^ string_of_int j in
                       (lab, plan cx msg (match List.assoc_opt lab ifs with Some t -> t | None -> Ty.Unknown))) fts in
                   (l, fields))
                 cs) in
          (fun st ->
            let l, fields = ctors.(int_of_float (next st)) in
            (* the fields in order (List.map's order is not promised) *)
            let vals = List.fold_left (fun acc (lab, p) -> let v = p st in (lab, v) :: acc) [] fields in
            Value.Inj (l, Value.Record (List.rev vals)))
        | t -> failwith ("decode: a value of type " ^ Ty.show t)
    in
    r := p;
    p

let decode (cx : Towasm.cx) (msg : Ty.t) (t : Ty.t) (rd : reader) : Value.t =
  let mk = Ty.show msg in
  if mk <> !plans_for then (Hashtbl.reset plans; plans_for := mk);
  (plan cx msg t) { rd; pos = 0 }
