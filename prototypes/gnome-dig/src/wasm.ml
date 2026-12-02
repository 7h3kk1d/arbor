(* gnome-dig: a small typed IR and its WebAssembly binary encoding.

   The IR is what an arbor compiler would lower typed terms to: functions
   over unboxed i32/f64 and GC references, expressions as trees (the
   emitter turns them into stack code), lets as locals, several results
   where arbor has a record that is only taken apart (scalar replacement),
   and loops as tail calls (return_call). Types are WasmGC structs and
   arrays in one recursive group, so a list can point at itself.

   One module per emission; an arbor pipeline would emit per term (cached by
   hash) and link, with a single optimizing pass (Binaryen) at the end. *)

type vt = I32 | I64 | F32 | F64 | Ref of bool * int (* nullable?, type index *) | Any (* anyref *)
type storage = V of vt | I8 | I16
type comp = Struct of (storage * bool) list | Array of storage * bool (* mutable? *) | Func of vt list * vt list

type ex =
  | I32c of int
  | F64c of float
  | I64c of int
  | Get of string
  | Set of string * ex
  | Op of int * ex list                    (* a one-byte opcode applied to its operands *)
  | GC of int * int list * ex list         (* 0xfb sub-opcode, immediates, operands *)
  | If of vt list * ex * ex * ex
  | When of ex * ex                        (* if with no results *)
  | Call of string * ex list
  | RCall of string * ex list              (* return_call: the tail call *)
  | Seq of ex list
  | Let of string * vt * ex * ex
  | LetM of (string * vt) list * ex * ex   (* bind several results *)
  | Multi of ex list                       (* several results *)
  | Loop of vt list * ex                  (* a loop the body of a function can continue *)
  | Continue of string list * ex list    (* set these parameters, go round the loop again *)
  | RefFunc of string                    (* a reference to a function (declared in an element segment) *)
  | CallRef of int * ex list             (* call_ref through a function type: args, then the reference *)
  | Unreachable
  | Store of int * int * ex * ex          (* opcode (f64.store 0x39, i32.store8 0x3a, i32.store 0x36), alignment, address, value *)
  | Load of int * int * ex                (* opcode (i32.load8_u 0x2d), alignment, address *)
  | MemSize
  | MemGrow of ex
  | TableGet of int * ex
  | TableSet of int * ex * ex
  | TableGrow of int * ex * ex           (* table.grow t: init value, delta (returns the old size) *)
  | TableSize of int
  | RefNull of int
  | RefCast of bool * int * ex           (* ref.cast to (ref null? t) *)
  | RefTest of bool * int * ex           (* ref.test: is it a (ref null? t) *)
  | ArrayNewFixed of int * ex list
  | GGet of string
  | GSet of string * ex
  | Drop of ex
  | Nop

type func = { name : string; params : (string * vt) list; results : vt list; body : ex; export : bool }

(* ---- encoding ---------------------------------------------------------------------- *)

let buf_uleb b n = let rec go n = let byte = n land 0x7f and rest = n lsr 7 in
    if rest = 0 then Buffer.add_char b (Char.chr byte) else (Buffer.add_char b (Char.chr (byte lor 0x80)); go rest) in go n
let buf_sleb b n = let rec go n = let byte = n land 0x7f and rest = n asr 7 in
    if (rest = 0 && byte land 0x40 = 0) || (rest = -1 && byte land 0x40 <> 0) then Buffer.add_char b (Char.chr byte)
    else (Buffer.add_char b (Char.chr (byte lor 0x80)); go rest) in go n
let buf_f64 b x = let v = Int64.bits_of_float x in for i = 0 to 7 do Buffer.add_char b (Char.chr (Int64.to_int (Int64.logand (Int64.shift_right_logical v (8 * i)) 0xffL))) done
let buf_name b s = buf_uleb b (String.length s); Buffer.add_string b s
let buf_vec b items f = buf_uleb b (List.length items); List.iter f items
let section out id content = Buffer.add_char out (Char.chr id); buf_uleb out (Buffer.length content); Buffer.add_buffer out content

let buf_vt b = function
  | I32 -> Buffer.add_char b '\x7f' | I64 -> Buffer.add_char b '\x7e' | F32 -> Buffer.add_char b '\x7d' | F64 -> Buffer.add_char b '\x7c'
  | Ref (null, t) -> Buffer.add_char b (if null then '\x63' else '\x64'); buf_sleb b t
  | Any -> Buffer.add_char b '\x6e'

let buf_storage b = function V t -> buf_vt b t | I8 -> Buffer.add_char b '\x78' | I16 -> Buffer.add_char b '\x77'

exception Error of string

type global = { gname : string; gty : vt; ginit : ex }

(* memory: Some pages (exported as "memory"); tables: that many anyref tables *)
let emit_module ?(globals : global list = []) ?(memory : int option) ?(tables = 0) (types : comp list) (funcs : func list) : string =
  let ntypes = List.length types in
  (* function types (and multi-result block types), after the rec group *)
  let ftypes = ref [] in
  let ftype params results =
    let key = (params, results) in
    let rec find i = function [] -> None | k :: rest -> if k = key then Some i else find (i + 1) rest in
    match find 0 (List.rev !ftypes) with
    | Some i -> ntypes + i
    | None -> ftypes := key :: !ftypes; ntypes + List.length !ftypes - 1
  in
  let findex = Hashtbl.create 64 in
  List.iteri (fun i f -> Hashtbl.replace findex f.name i) funcs;
  let fidx name = match Hashtbl.find_opt findex name with Some i -> i | None -> raise (Error ("no function " ^ name)) in
  let gindex = Hashtbl.create 16 in
  List.iteri (fun i g -> Hashtbl.replace gindex g.gname i) globals;
  let gidx name = match Hashtbl.find_opt gindex name with Some i -> i | None -> raise (Error ("no global " ^ name)) in
  let in_group ps rs =
    let rec find i = function [] -> None | Func (p, r) :: _ when p = ps && r = rs -> Some i | _ :: rest -> find (i + 1) rest in
    find 0 types in
  let sigs = List.map (fun f ->
      let ps = List.map snd f.params in
      match in_group ps f.results with Some i -> i | None -> ftype ps f.results) funcs in
  let referenced = ref [] in
  (* code *)
  let code = Buffer.create 4096 in
  buf_uleb code (List.length funcs);
  List.iter
    (fun f ->
      let locals = ref [] in
      let idx = Hashtbl.create 32 in
      List.iteri (fun i (n, _) -> Hashtbl.replace idx n i) f.params;
      let next = ref (List.length f.params) in
      let local n t =
        match Hashtbl.find_opt idx n with
        | Some i -> i
        | None -> Hashtbl.replace idx n !next; locals := t :: !locals; incr next; !next - 1
      in
      let lix n = match Hashtbl.find_opt idx n with Some i -> i | None -> raise (Error (f.name ^ ": no local " ^ n)) in
      let b = Buffer.create 1024 in
      let op c = Buffer.add_char b (Char.chr c) in
      let blocktype = function
        | [] -> op 0x40
        | [ t ] -> buf_vt b t
        | ts -> buf_sleb b (ftype [] ts)
      in
      (* labels: how many blocks enclose this point, and at what depth the loop sits *)
      let depth = ref 0 and loop_at = ref (-1) in
      let block f = incr depth; f (); decr depth in
      let rec go = function
        | I32c n -> op 0x41; buf_sleb b n
        | F64c x -> op 0x44; buf_f64 b x
        | I64c n -> op 0x42; buf_sleb b n
        | Get n -> op 0x20; buf_uleb b (lix n)
        | Set (n, e) -> go e; op 0x21; buf_uleb b (lix n)
        | Op (c, es) -> List.iter go es; op c
        | GC (c, imms, es) -> List.iter go es; op 0xfb; buf_uleb b c; List.iter (buf_uleb b) imms
        | If (ts, c, t, e) -> go c; op 0x04; blocktype ts; block (fun () -> go t; op 0x05; go e); op 0x0b
        | When (c, t) -> go c; op 0x04; op 0x40; block (fun () -> go t); op 0x0b
        | Loop (ts, body) ->
          op 0x03; blocktype ts;
          let saved = !loop_at in
          block (fun () -> loop_at := !depth; go body);
          loop_at := saved; op 0x0b
        | Continue (ps, args) ->
          List.iter go args;
          List.iter (fun n -> op 0x21; buf_uleb b (lix n)) (List.rev ps);
          if !loop_at < 0 then raise (Error "continue outside a loop");
          op 0x0c; buf_uleb b (!depth - !loop_at)
        | Call (n, es) -> List.iter go es; op 0x10; buf_uleb b (fidx n)
        | RCall (n, es) -> List.iter go es; op 0x12; buf_uleb b (fidx n)
        | Seq es -> List.iter go es
        | Let (n, t, e, body) -> go e; op 0x21; buf_uleb b (local n t); go body
        | LetM (bs, e, body) -> go e; List.iter (fun (n, t) -> op 0x21; buf_uleb b (local n t)) (List.rev bs); go body
        | Multi es -> List.iter go es
        | RefNull t -> op 0xd0; buf_sleb b t
        | RefFunc n -> op 0xd2; buf_uleb b (fidx n); if not (List.mem n !referenced) then referenced := n :: !referenced
        | CallRef (t, es) -> List.iter go es; op 0x14; buf_uleb b t
        | Unreachable -> op 0x00
        | Store (c, align, addr, v) -> go addr; go v; op c; buf_uleb b align; buf_uleb b 0
        | Load (c, align, addr) -> go addr; op c; buf_uleb b align; buf_uleb b 0
        | MemSize -> op 0x3f; op 0x00
        | MemGrow e -> go e; op 0x40; op 0x00
        | TableGet (t, i) -> go i; op 0x25; buf_uleb b t
        | TableSet (t, i, v) -> go i; go v; op 0x26; buf_uleb b t
        | TableGrow (t, v, n) -> go v; go n; op 0xfc; buf_uleb b 15; buf_uleb b t
        | TableSize t -> op 0xfc; buf_uleb b 16; buf_uleb b t
        | RefCast (null, t, e) -> go e; op 0xfb; buf_uleb b (if null then 0x17 else 0x16); buf_sleb b t
        | RefTest (null, t, e) -> go e; op 0xfb; buf_uleb b (if null then 0x15 else 0x14); buf_sleb b t
        | ArrayNewFixed (t, es) -> List.iter go es; op 0xfb; buf_uleb b 0x08; buf_uleb b t; buf_uleb b (List.length es)
        | GGet n -> op 0x23; buf_uleb b (gidx n)
        | GSet (n, e) -> go e; op 0x24; buf_uleb b (gidx n)
        | Drop e -> go e; op 0x1a
        | Nop -> ()
      in
      (* locals are declared as they are met: emit the body once to collect them *)
      go f.body; op 0x0b;
      let body = Buffer.contents b in
      let fb = Buffer.create (String.length body + 64) in
      let ls = List.rev !locals in
      buf_uleb fb (List.length ls);
      List.iter (fun t -> buf_uleb fb 1; buf_vt fb t) ls;
      Buffer.add_string fb body;
      buf_uleb code (Buffer.length fb); Buffer.add_buffer code fb)
    funcs;
  (* types: the rec group, then the function types *)
  let ty = Buffer.create 512 in
  let ft = List.rev !ftypes in
  buf_uleb ty (1 + List.length ft);
  Buffer.add_char ty '\x4e'; buf_uleb ty ntypes;
  List.iter
    (function
      | Struct fs -> Buffer.add_char ty '\x5f'; buf_vec ty fs (fun (s, m) -> buf_storage ty s; Buffer.add_char ty (if m then '\x01' else '\x00'))
      | Array (s, m) -> Buffer.add_char ty '\x5e'; buf_storage ty s; Buffer.add_char ty (if m then '\x01' else '\x00')
      | Func (ps, rs) -> Buffer.add_char ty '\x60'; buf_vec ty ps (buf_vt ty); buf_vec ty rs (buf_vt ty))
    types;
  List.iter (fun (ps, rs) -> Buffer.add_char ty '\x60'; buf_vec ty ps (buf_vt ty); buf_vec ty rs (buf_vt ty)) ft;
  let fs = Buffer.create 64 in
  buf_vec fs sigs (buf_uleb fs);
  let ex = Buffer.create 256 in
  let exported = List.filter_map (fun f -> if f.export then Some f.name else None) funcs in
  let mem_export = (match memory with Some _ -> 1 | None -> 0) in
  buf_uleb ex (List.length exported + mem_export);
  List.iter (fun n -> buf_name ex n; Buffer.add_char ex '\x00'; buf_uleb ex (fidx n)) exported;
  if mem_export = 1 then (buf_name ex "memory"; Buffer.add_char ex '\x02'; buf_uleb ex 0);
  (* globals: mutable, initialised by a constant (a const or ref.null) *)
  let gs = Buffer.create 64 in
  buf_vec gs globals (fun g ->
      buf_vt gs g.gty; Buffer.add_char gs '\x01';
      (match g.ginit with
       | I32c n -> Buffer.add_char gs '\x41'; buf_sleb gs n
       | F64c x -> Buffer.add_char gs '\x44'; buf_f64 gs x
       | RefNull t -> Buffer.add_char gs '\xd0'; buf_sleb gs t
       | _ -> raise (Error "a global's initial value must be a constant"));
      Buffer.add_char gs '\x0b');
  let out = Buffer.create 8192 in
  Buffer.add_string out "\x00asm\x01\x00\x00\x00";
  (* the functions referenced by ref.func: one declarative element segment *)
  let el = Buffer.create 64 in
  buf_uleb el 1; buf_uleb el 3; Buffer.add_char el '\x00';
  buf_vec el (List.rev !referenced) (fun n -> buf_uleb el (fidx n));
  let tb = Buffer.create 16 in
  buf_uleb tb tables; for _ = 1 to tables do Buffer.add_char tb '\x6e'; Buffer.add_char tb '\x00'; buf_uleb tb 0 done;
  let mm = Buffer.create 16 in
  (match memory with Some p -> buf_uleb mm 1; Buffer.add_char mm '\x00'; buf_uleb mm p | None -> ());
  section out 1 ty; section out 3 fs;
  if tables > 0 then section out 4 tb;
  if memory <> None then section out 5 mm;
  if globals <> [] then section out 6 gs; section out 7 ex;
  if !referenced <> [] then section out 9 el;
  section out 10 code;
  (* the custom "name" section: function names, for profiles and stack traces *)
  let names = Buffer.create 1024 in
  buf_name names "name";
  let sub = Buffer.create 1024 in
  buf_vec sub (List.mapi (fun i f -> (i, f.name)) funcs) (fun (i, n) -> buf_uleb sub i; buf_name sub n);
  Buffer.add_char names '\x01'; buf_uleb names (Buffer.length sub); Buffer.add_buffer names sub;
  section out 0 names;
  Buffer.contents out

(* ---- opcodes, as functions of their operands ----------------------------------------- *)
let i32_eqz a = Op (0x45, [ a ])
let i32_eq a b = Op (0x46, [ a; b ]) let i32_ne a b = Op (0x47, [ a; b ])
let i32_lt a b = Op (0x48, [ a; b ]) let i32_gt a b = Op (0x4a, [ a; b ])
let i32_le a b = Op (0x4c, [ a; b ]) let i32_ge a b = Op (0x4e, [ a; b ])
let i32_add a b = Op (0x6a, [ a; b ]) let i32_sub a b = Op (0x6b, [ a; b ]) let i32_mul a b = Op (0x6c, [ a; b ])
let i32_div a b = Op (0x6d, [ a; b ]) let i32_rem a b = Op (0x6f, [ a; b ])
let i32_and a b = Op (0x71, [ a; b ]) let i32_or a b = Op (0x72, [ a; b ])
let i32_shr a b = Op (0x75, [ a; b ])
let f64_eq a b = Op (0x61, [ a; b ]) let f64_lt a b = Op (0x63, [ a; b ]) let f64_gt a b = Op (0x64, [ a; b ])
let f64_le a b = Op (0x65, [ a; b ]) let f64_ge a b = Op (0x66, [ a; b ])
let f64_add a b = Op (0xa0, [ a; b ]) let f64_sub a b = Op (0xa1, [ a; b ]) let f64_mul a b = Op (0xa2, [ a; b ]) let f64_div a b = Op (0xa3, [ a; b ])
let f64_of_i32 a = Op (0xb7, [ a ])
let f32_demote a = Op (0xb6, [ a ]) let f64_promote a = Op (0xbb, [ a ])
let f32_round a = f64_promote (f32_demote a)          (* arbor's #f32 *)
let ref_is_null a = Op (0xd1, [ a ])
let ref_as_non_null a = Op (0xd4, [ a ])
let struct_new t es = GC (0x00, [ t ], es)
let struct_get t f e = GC (0x02, [ t; f ], [ e ])
let array_new t init n = GC (0x06, [ t ], [ init; n ])
let array_new_default t n = GC (0x07, [ t ], [ n ])
let array_get t a i = GC (0x0b, [ t ], [ a; i ])
let array_set t a i v = GC (0x0e, [ t ], [ a; i; v ])
let array_len a = GC (0x0f, [], [ a ])
let array_copy dt st d di s si n = GC (0x11, [ dt; st ], [ d; di; s; si; n ])
let and_ a b = If ([ I32 ], a, b, I32c 0)
let or_ a b = If ([ I32 ], a, I32c 1, b)

let i64_eq a b = Op (0x51, [ a; b ])
let i64_of_f64_bits a = Op (0xbd, [ a ])
let i32_of_f32_bits a = Op (0xbc, [ a ])
let f64_ne a b = Op (0x62, [ a; b ])
let i32_xor a b = Op (0x73, [ a; b ])
let i32_shl a b = Op (0x74, [ a; b ])
let i32_shr_u a b = Op (0x76, [ a; b ])
let f64_floor a = Op (0x9c, [ a ])
let f64_trunc a = Op (0x9d, [ a ])
let f64_nearest a = Op (0x9e, [ a ])
let f64_sqrt a = Op (0x9f, [ a ])
let i32_of_f64 a = Op (0xaa, [ a ])           (* i32.trunc_f64_s: traps outside Int *)
let array_get_u t a i = GC (0x0d, [ t ], [ a; i ])

(* a function whose tail calls to itself become a loop: the parameters set, round again *)
let loop_self (f : func) : func =
  let found = ref false in
  let params = List.map fst f.params in
  let rec tr = function
    | RCall (n, args) when n = f.name -> found := true; Continue (params, args)
    | If (ts, c, a, b) -> If (ts, c, tr a, tr b)
    | Let (n, t, e, body) -> Let (n, t, e, tr body)
    | LetM (bs, e, body) -> LetM (bs, e, tr body)
    | Seq es -> (match List.rev es with last :: rest -> Seq (List.rev rest @ [ tr last ]) | [] -> Seq [])
    | e -> e
  in
  let body = tr f.body in
  if !found then { f with body = Loop (f.results, body) } else f

(* every type index in the IR rewritten by f: a fragment compiled in another session uses that
   session's type numbering; loading it maps its indices into this one's *)
let map_vt f = function Ref (n, t) -> Ref (n, f t) | v -> v
let rec map_types (f : int -> int) (e : ex) : ex =
  let g = map_types f and vts = List.map (map_vt f) in
  match e with
  | I32c _ | F64c _ | I64c _ | Get _ | Nop | Unreachable | MemSize | GGet _ | RefFunc _ -> e
  | Set (n, e) -> Set (n, g e)
  | Op (c, es) -> Op (c, List.map g es)
  | GC (c, imms, es) ->
    (* the sub-opcodes whose first immediate is a type (array.copy: both are) *)
    let imms = (match c, imms with
        | 0x11, [ a; b ] -> [ f a; f b ]
        | (0x00 | 0x01 | 0x02 | 0x03 | 0x04 | 0x05 | 0x06 | 0x07 | 0x08 | 0x0b | 0x0c | 0x0d | 0x0e | 0x10), t :: rest -> f t :: rest
        | _ -> imms) in
    GC (c, imms, List.map g es)
  | If (ts, c, a, b) -> If (vts ts, g c, g a, g b)
  | When (c, a) -> When (g c, g a)
  | Call (n, es) -> Call (n, List.map g es)
  | RCall (n, es) -> RCall (n, List.map g es)
  | Seq es -> Seq (List.map g es)
  | Let (n, t, a, b) -> Let (n, map_vt f t, g a, g b)
  | LetM (bs, a, b) -> LetM (List.map (fun (n, t) -> (n, map_vt f t)) bs, g a, g b)
  | Multi es -> Multi (List.map g es)
  | Loop (ts, b) -> Loop (vts ts, g b)
  | Continue (ps, es) -> Continue (ps, List.map g es)
  | CallRef (t, es) -> CallRef (f t, List.map g es)
  | Store (c, a, x, y) -> Store (c, a, g x, g y)
  | Load (c, a, x) -> Load (c, a, g x)
  | MemGrow x -> MemGrow (g x)
  | TableGet (t, x) -> TableGet (t, g x)
  | TableSet (t, x, y) -> TableSet (t, g x, g y)
  | TableGrow (t, x, y) -> TableGrow (t, g x, g y)
  | TableSize _ -> e
  | RefNull t -> RefNull (f t)
  | RefCast (n, t, x) -> RefCast (n, f t, g x)
  | RefTest (n, t, x) -> RefTest (n, f t, g x)
  | ArrayNewFixed (t, es) -> ArrayNewFixed (f t, List.map g es)
  | GSet (n, x) -> GSet (n, g x)
  | Drop x -> Drop (g x)

let map_func_types f (fn : func) : func =
  { fn with params = List.map (fun (n, t) -> (n, map_vt f t)) fn.params; results = List.map (map_vt f) fn.results; body = map_types f fn.body }
